/* clang-format off */
#[modes]

mode_default =

#[specializations]

#[vertex]

#include "stdlib_inc.glsl"

// Baked bone animation for MultiMesh crowds on Compatibility (docs/ideas/mobile-animated-crowds.md): one point per bone
// of every animated instance, captured with transform feedback. The same sampling as renderer_rd's
// multimesh_animation.glsl, with two clips carried by the instance instead of a clip table.

// Per instance.
layout(location = 0) in highp vec4 place_0; // Rows of the placement.
layout(location = 1) in highp vec4 place_1;
layout(location = 2) in highp vec4 place_2;
layout(location = 3) in highp vec4 clip_a; // First frame, frame count, seconds, loops (> 0) or holds its last frame (0).
layout(location = 4) in highp vec4 clip_b; // The clip it blends to.
layout(location = 5) in highp vec4 playback; // Blend weight, rate, offset (seconds).

/* clang-format on */
out highp vec4 out_row_0; //tfb:
out highp vec4 out_row_1; //tfb:
out highp vec4 out_row_2; //tfb:

// Skin matrix of each bone per baked frame, three texels (rows), matrices_per_row matrices to a texture row.
uniform highp sampler2D frames_texture; // texunit:0
uniform highp int bone_count;
uniform highp int matrices_per_row;
uniform highp float time;

void read_skin(int p_frame, int p_bone, out highp vec4 r0, out highp vec4 r1, out highp vec4 r2) {
	int index = p_frame * bone_count + p_bone;
	ivec2 texel = ivec2((index % matrices_per_row) * 3, index / matrices_per_row);
	r0 = texelFetch(frames_texture, texel, 0);
	r1 = texelFetch(frames_texture, texel + ivec2(1, 0), 0);
	r2 = texelFetch(frames_texture, texel + ivec2(2, 0), 0);
}

void sample_clip(highp vec4 p_clip, highp float p_phase, int p_bone, out highp vec4 r0, out highp vec4 r1, out highp vec4 r2) {
	int first = int(p_clip.x);
	int count = max(int(p_clip.y), 1);
	int f0;
	int f1;
	highp float pos;
	if (p_clip.w > 0.0) {
		// Looping clips are baked over [0, length): the frame after the last is the first.
		pos = fract(p_phase) * float(count);
		f0 = min(int(pos), count - 1);
		f1 = (f0 + 1) % count;
	} else {
		pos = clamp(p_phase, 0.0, 1.0) * float(count - 1);
		f0 = min(int(pos), count - 1);
		f1 = min(f0 + 1, count - 1);
	}
	highp float w = pos - floor(pos);
	read_skin(first + f0, p_bone, r0, r1, r2);
	if (w > 0.0 && f1 != f0) {
		highp vec4 b0;
		highp vec4 b1;
		highp vec4 b2;
		read_skin(first + f1, p_bone, b0, b1, b2);
		r0 = mix(r0, b0, w);
		r1 = mix(r1, b1, w);
		r2 = mix(r2, b2, w);
	}
}

void main() {
	int bone = gl_VertexID;
	// Both clips play on the first clip's normalized phase (a sync group: walk and run keep their feet together).
	highp float phase = (time * playback.y + playback.z) / clip_a.z;
	highp vec4 s0;
	highp vec4 s1;
	highp vec4 s2;
	sample_clip(clip_a, phase, bone, s0, s1, s2);
	if (playback.x > 0.0) {
		highp vec4 t0;
		highp vec4 t1;
		highp vec4 t2;
		sample_clip(clip_b, phase, bone, t0, t1, t2);
		s0 = mix(s0, t0, playback.x);
		s1 = mix(s1, t1, playback.x);
		s2 = mix(s2, t2, playback.x);
	}
	// Placement * skin.
	out_row_0 = place_0.x * s0 + place_0.y * s1 + place_0.z * s2 + vec4(0.0, 0.0, 0.0, place_0.w);
	out_row_1 = place_1.x * s0 + place_1.y * s1 + place_1.z * s2 + vec4(0.0, 0.0, 0.0, place_1.w);
	out_row_2 = place_2.x * s0 + place_2.y * s1 + place_2.z * s2 + vec4(0.0, 0.0, 0.0, place_2.w);
}

/* clang-format off */
#[fragment]

void main() {
}
/* clang-format on */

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
layout(location = 6) in highp vec4 previous_0; // Rows of the placement it comes from.
layout(location = 7) in highp vec4 previous_1;
layout(location = 8) in highp vec4 previous_2;

/* clang-format on */
out highp vec4 out_row_0; //tfb:
out highp vec4 out_row_1; //tfb:
out highp vec4 out_row_2; //tfb:

// Skin matrix of each bone per baked frame, three texels (rows), matrices_per_row matrices to a texture row.
uniform highp sampler2D frames_texture; // texunit:0
uniform highp int bone_count;
uniform highp int matrices_per_row;
uniform highp float time;
// How far along the way from its previous placement each instance is drawn.
uniform highp float fraction;

// Where the instance is drawn. MultiMeshPoseSchedule::blend_placement() does the same.
void drawn_placement(out highp vec4 p0, out highp vec4 p1, out highp vec4 p2) {
	p0 = place_0;
	p1 = place_1;
	p2 = place_2;
	if (fraction >= 1.0) {
		return;
	}
	// Each axis turns and stretches; half a turn has no way to go, and takes the nearer end.
	highp vec3 before = sqrt(previous_0.xyz * previous_0.xyz + previous_1.xyz * previous_1.xyz + previous_2.xyz * previous_2.xyz);
	highp vec3 now = sqrt(p0.xyz * p0.xyz + p1.xyz * p1.xyz + p2.xyz * p2.xyz);
	if (any(lessThanEqual(min(before, now), vec3(0.0)))) {
		return; // Hidden at either end, or without a previous placement: it jumps.
	}
	highp vec4 m0 = mix(previous_0, p0, fraction);
	highp vec4 m1 = mix(previous_1, p1, fraction);
	highp vec4 m2 = mix(previous_2, p2, fraction);
	highp vec3 straight = sqrt(m0.xyz * m0.xyz + m1.xyz * m1.xyz + m2.xyz * m2.xyz);
	highp vec3 wanted = mix(before, now, fraction);
	bvec3 half_turn = lessThan(straight, wanted * 1e-3);
	highp vec3 stretch = wanted / max(straight, wanted * 1e-3);
	bool late = fraction >= 0.5;
	p0 = vec4(mix(m0.xyz * stretch, late ? p0.xyz : previous_0.xyz, half_turn), m0.w);
	p1 = vec4(mix(m1.xyz * stretch, late ? p1.xyz : previous_1.xyz, half_turn), m1.w);
	p2 = vec4(mix(m2.xyz * stretch, late ? p2.xyz : previous_2.xyz, half_turn), m2.w);
}

void add_skin(int p_frame, int p_bone, highp float p_weight, inout highp vec4 r0, inout highp vec4 r1, inout highp vec4 r2) {
	int index = p_frame * bone_count + p_bone;
	ivec2 texel = ivec2((index % matrices_per_row) * 3, index / matrices_per_row);
	r0 += texelFetch(frames_texture, texel, 0) * p_weight;
	r1 += texelFetch(frames_texture, texel + ivec2(1, 0), 0) * p_weight;
	r2 += texelFetch(frames_texture, texel + ivec2(2, 0), 0) * p_weight;
}

// A Catmull-Rom curve through the four nearest baked frames.
void sample_clip(highp vec4 p_clip, highp float p_phase, int p_bone, out highp vec4 r0, out highp vec4 r1, out highp vec4 r2) {
	int first = int(p_clip.x);
	int count = max(int(p_clip.y), 1);
	bool loops = p_clip.w > 0.0;
	highp float pos = loops ? fract(p_phase) * float(count) : clamp(p_phase, 0.0, 1.0) * float(count - 1);
	int f = min(int(pos), count - 1);
	highp float w = pos - floor(pos);
	highp vec4 weights = 0.5 * vec4(w * (w * (2.0 - w) - 1.0), w * w * (3.0 * w - 5.0) + 2.0, w * (w * (4.0 - 3.0 * w) + 1.0), w * w * (w - 1.0));
	ivec4 frames;
	if (loops) {
		// Looping clips are baked over [0, length): the frame after the last is the first.
		frames = (ivec4(f) + ivec4(count - 1, 0, 1, 2)) % count;
	} else {
		// Past either end, the curve goes on straight.
		if (f == 0) {
			weights.yz += weights.x * vec2(2.0, -1.0);
			weights.x = 0.0;
		}
		if (f + 2 >= count) {
			weights.zy += weights.w * vec2(2.0, -1.0);
			weights.w = 0.0;
		}
		frames = clamp(ivec4(f) + ivec4(-1, 0, 1, 2), ivec4(0), ivec4(count - 1));
	}
	r0 = vec4(0.0);
	r1 = vec4(0.0);
	r2 = vec4(0.0);
	add_skin(first + frames.x, p_bone, weights.x, r0, r1, r2);
	add_skin(first + frames.y, p_bone, weights.y, r0, r1, r2);
	add_skin(first + frames.z, p_bone, weights.z, r0, r1, r2);
	add_skin(first + frames.w, p_bone, weights.w, r0, r1, r2);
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
	highp vec4 p0;
	highp vec4 p1;
	highp vec4 p2;
	drawn_placement(p0, p1, p2);
	out_row_0 = p0.x * s0 + p0.y * s1 + p0.z * s2 + vec4(0.0, 0.0, 0.0, p0.w);
	out_row_1 = p1.x * s0 + p1.y * s1 + p1.z * s2 + vec4(0.0, 0.0, 0.0, p1.w);
	out_row_2 = p2.x * s0 + p2.y * s1 + p2.z * s2 + vec4(0.0, 0.0, 0.0, p2.w);
}

/* clang-format off */
#[fragment]

void main() {
}
/* clang-format on */

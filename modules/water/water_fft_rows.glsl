#[compute]
#version 450

// The whole Stockham FFT of a few rows (or columns) in one workgroup, in shared memory, instead of one dispatch
// per butterfly stage through global memory (water_fft.glsl). The four transforms of a step (height + x
// displacement, z displacement, and the two derivative pairs) are batched along z, so a step is two dispatches:
// rows, then columns.
//
// Radix 8 (Govindaraju et al., "High Performance Discrete Fourier Transforms on Graphics Processors", SC 2008;
// its two tier form, registers inside a stage and shared memory between stages, in Bergach, arXiv:2603.27569,
// 2026): a thread holds eight points of a line in registers and works three butterfly levels out at once, so a
// 256 point line goes through shared memory twice instead of eight times. What log2(N) leaves over is a last stage
// of radix 4 or 2 on the same eight points. A phone's shared memory is ordinary cached memory, so those trips were
// most of the transform's cost there.
//
// A group takes as many lines as fit 1024 points. Neighbouring threads load neighbouring points, on columns too,
// where one line alone would touch a new cache line with every load.
//
// Built once per N: water_fft_rows.h writes LOG2N, 3 to 10.

#define LOG2N 8

#define N (1 << LOG2N)
#define THREADS (N / 8) // of one line
#if LOG2N >= 5
#define LINES (1024 / N)
#else
#define LINES N
#endif
#define STAGES (LOG2N / 3) // of radix 8
#define REST (LOG2N % 3) // what is left: 2 a radix 4 stage, 1 a radix 2 stage

layout(local_size_x = THREADS * LINES, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std140) uniform Params {
	ivec4 p; // z = horiz (1 rows, 0 columns), the rest unused
};

layout(set = 0, binding = 1, std430) restrict readonly buffer In0 {
	vec2 in0[];
};
layout(set = 0, binding = 2, std430) restrict readonly buffer In1 {
	vec2 in1[];
};
layout(set = 0, binding = 3, std430) restrict readonly buffer In2 {
	vec2 in2[];
};
layout(set = 0, binding = 4, std430) restrict readonly buffer In3 {
	vec2 in3[];
};
layout(set = 0, binding = 5, std430) restrict writeonly buffer Out0 {
	vec2 out0[];
};
layout(set = 0, binding = 6, std430) restrict writeonly buffer Out1 {
	vec2 out1[];
};
layout(set = 0, binding = 7, std430) restrict writeonly buffer Out2 {
	vec2 out2[];
};
layout(set = 0, binding = 8, std430) restrict writeonly buffer Out3 {
	vec2 out3[];
};

shared vec2 buf[2][N * LINES];

vec2 cmul(vec2 a, vec2 b) {
	return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

vec2 cis(float a) {
	return vec2(cos(a), sin(a));
}

vec2 mul_i(vec2 a) {
	return vec2(-a.y, a.x);
}

// Written out rather than looped: a register array indexed by a loop variable goes through the stack on phones.
#define EACH_POINT(M_DO) M_DO(0) M_DO(1) M_DO(2) M_DO(3) M_DO(4) M_DO(5) M_DO(6) M_DO(7)

vec2 v[8];

// The eight point transform, exp(+i).
void fft8() {
	const float s = 0.70710678118;
	vec2 a0 = v[0] + v[4];
	vec2 a1 = v[0] - v[4];
	vec2 a2 = v[2] + v[6];
	vec2 a3 = mul_i(v[2] - v[6]);
	vec2 a4 = v[1] + v[5];
	vec2 a5 = v[1] - v[5];
	vec2 a6 = v[3] + v[7];
	vec2 a7 = mul_i(v[3] - v[7]);
	vec2 e0 = a0 + a2;
	vec2 e1 = a1 + a3;
	vec2 e2 = a0 - a2;
	vec2 e3 = a1 - a3;
	vec2 o0 = a4 + a6;
	vec2 o1 = a5 + a7;
	vec2 o2 = mul_i(a4 - a6);
	vec2 o3 = a5 - a7;
	o1 = vec2(o1.x - o1.y, o1.x + o1.y) * s;
	o3 = vec2(-o3.x - o3.y, o3.x - o3.y) * s;
	v[0] = e0 + o0;
	v[1] = e1 + o1;
	v[2] = e2 + o2;
	v[3] = e3 + o3;
	v[4] = e0 - o0;
	v[5] = e1 - o1;
	v[6] = e2 - o2;
	v[7] = e3 - o3;
}

// To shared memory after the stage that joined ns points, and back in the next stage's order.
void trade(int t, int l, int ns, int side) {
	int to = l * N + (t / ns) * ns * 8 + t % ns;
	int from = l * N + t;
#define SHARE(r) buf[side][to + r * ns] = v[r];
#define TAKE(r) v[r] = buf[side][from + r * THREADS];
	EACH_POINT(SHARE)
	barrier();
	EACH_POINT(TAKE)
}

// A later radix 8 stage: the points' twiddles, then the transform. ns points are joined already.
void stage8(int t, int ns) {
	float ang = 6.28318530718 * float(t % ns) / float(ns * 8);
	vec2 w1 = cis(ang);
	vec2 w2 = cis(ang * 2.0);
	vec2 w3 = cmul(w1, w2);
	vec2 w4 = cis(ang * 4.0);
	v[1] = cmul(v[1], w1);
	v[2] = cmul(v[2], w2);
	v[3] = cmul(v[3], w3);
	v[4] = cmul(v[4], w4);
	v[5] = cmul(v[5], cmul(w4, w1));
	v[6] = cmul(v[6], cmul(w4, w2));
	v[7] = cmul(v[7], cmul(w4, w3));
	fft8();
}

#if REST == 2
// The last stage, radix 4, on points b, b + 2, b + 4 and b + 6.
#define LAST(b) { \
	float ang = 6.28318530718 * float(t + b * THREADS) / float(N); \
	vec2 w1 = cis(ang); \
	vec2 w2 = cis(ang * 2.0); \
	vec2 x1 = cmul(v[b + 2], w1); \
	vec2 x2 = cmul(v[b + 4], w2); \
	vec2 x3 = cmul(v[b + 6], cmul(w1, w2)); \
	vec2 a0 = v[b] + x2; \
	vec2 a1 = v[b] - x2; \
	vec2 a2 = x1 + x3; \
	vec2 a3 = mul_i(x1 - x3); \
	v[b] = a0 + a2; \
	v[b + 2] = a1 + a3; \
	v[b + 4] = a0 - a2; \
	v[b + 6] = a1 - a3; \
}
#elif REST == 1
// The last stage, radix 2, on points b and b + 4.
#define LAST(b) { \
	vec2 x1 = cmul(v[b + 4], cis(6.28318530718 * float(t + b * THREADS) / float(N))); \
	v[b + 4] = v[b] - x1; \
	v[b] += x1; \
}
#endif

#define LOAD0(r) v[r] = in0[first + r * step];
#define LOAD1(r) v[r] = in1[first + r * step];
#define LOAD2(r) v[r] = in2[first + r * step];
#define LOAD3(r) v[r] = in3[first + r * step];
#define STORE0(r) out0[first + r * step] = v[r];
#define STORE1(r) out1[first + r * step] = v[r];
#define STORE2(r) out2[first + r * step] = v[r];
#define STORE3(r) out3[first + r * step] = v[r];

void main() {
	bool horiz = p.z == 1;
	int i = int(gl_LocalInvocationIndex);
	int t = horiz ? i % THREADS : i / LINES; // the thread's place in its line
	int l = horiz ? i / THREADS : i % LINES; // the line in the group
	int line = int(gl_WorkGroupID.y) * LINES + l;
	int field = int(gl_WorkGroupID.z);

	// The thread's points are t + r * THREADS in every stage, and in the result.
	int first = horiz ? line * N + t : t * N + line;
	int step = horiz ? THREADS : THREADS * N;
	if (field == 0) {
		EACH_POINT(LOAD0)
	} else if (field == 1) {
		EACH_POINT(LOAD1)
	} else if (field == 2) {
		EACH_POINT(LOAD2)
	} else {
		EACH_POINT(LOAD3)
	}
	fft8();

#if STAGES >= 2
	trade(t, l, 1, 0);
	stage8(t, 8);
#endif
#if STAGES >= 3
	trade(t, l, 8, 1);
	stage8(t, 64);
#endif
#if REST == 2
	trade(t, l, N / 32, STAGES == 2 ? 1 : 0);
	LAST(0)
	LAST(1)
#elif REST == 1
	trade(t, l, N / 16, STAGES == 2 ? 1 : 0);
	LAST(0)
	LAST(1)
	LAST(2)
	LAST(3)
#endif

	if (field == 0) {
		EACH_POINT(STORE0)
	} else if (field == 1) {
		EACH_POINT(STORE1)
	} else if (field == 2) {
		EACH_POINT(STORE2)
	} else {
		EACH_POINT(STORE3)
	}
}

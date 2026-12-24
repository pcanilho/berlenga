#[compute]
#version 450

// Character cloth on any GPU (RenderingDevice compute): position-based cloth
// on a region of a skinned mesh. Every particle has an animated target -- its
// linear-blend-skinned rest position -- and a max distance it may stray from
// it (0 = follows the animation exactly). Per frame:
//   MODE_SKIN       targets from this frame's bone matrices (previous kept for
//                   interpolating across substeps).
// Per substep:
//   MODE_INTEGRATE  pinned particles snap to their (interpolated) target, the
//                   rest take a Verlet step under gravity with damping, then
//                   are pulled part of the way back to the target (animation
//                   drive -- keeps the garment's authored shape).
//   MODE_DISTANCE   one colour batch of distance constraints (structural +
//                   bending). Within a batch no two constraints share a
//                   particle, so each thread can write its pair directly.
//   MODE_HASH_CLEAR / MODE_HASH_INSERT / MODE_SELF / MODE_SELF_APPLY
//                   (self collision, opt-in) particles into a spatial hash of
//                   thickness-sized cells, then every pair closer than the
//                   thickness that isn't that close at rest is pushed apart
//                   (Jacobi: each particle computes its own share, then all
//                   apply at once).
//   MODE_LIMITS     tethers (stay within the rest distance of the nearest
//                   pinned particle -- keeps long robes from stretching with
//                   few iterations), the backstop (no further inward, along
//                   the animated normal, than a small distance -- keeps
//                   clothing outside the body), the max-distance sphere
//                   around the animated target, then body capsules
//                   (interpolated across the substeps, so fast limbs don't
//                   jump through the cloth; last, so they win over the
//                   max distance).
// Once per frame after the substeps:
//   MODE_RESET      (first frame / teleport) particles placed on the animated pose.
//   MODE_OUTPUT     per-particle normal from the incident triangles, and
//                   position + normal written to RGBA32F images the render
//                   material reads (no CPU readback).

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

#define MODE_SKIN 0
#define MODE_INTEGRATE 1
#define MODE_DISTANCE 2
#define MODE_LIMITS 3
#define MODE_OUTPUT 4
#define MODE_RESET 5
#define MODE_HASH_CLEAR 6
#define MODE_HASH_INSERT 7
#define MODE_SELF 8
#define MODE_SELF_APPLY 9

layout(set = 0, binding = 0, std140) uniform Params {
	ivec4 counts; // x particles, y self-collision hash size (power of two), z substeps, w unused
	ivec4 counts2; // x capsules, y texture width, z bones, w boxes
	vec4 step; // x dt (substep), y damping (velocity kept per substep), z animation drive (fraction pulled to the target per substep), w stiffness
	vec4 gravity; // xyz gravity (m/s^2), w thickness (m)
	vec4 limits; // x tether slack (allowed stretch, e.g. 1.03), y tether stiffness, z capsule friction, w backstop distance (m, < 0 = off)
	// World -> source mesh local space (rows of a 3x4 affine transform). The
	// solver works in world space; the output images are in the source mesh's
	// space so the cloth renders through the same (possibly interpolated)
	// transform as the mesh it replaces.
	vec4 out_x;
	vec4 out_y;
	vec4 out_z;
	vec4 self_params; // x self-collision thickness (m), 0 = off; y this substep over the reference one (1/480 s), for rate-independent stiffness
	vec4 water; // x the water's surface (world y; very low = none), y drag rate toward the current (1/s), z share of gravity left under water (the fabric's weight less its buoyancy)
	vec4 water_flow; // xyz the current (m/s)
	// Where each array starts in the garment buffer (vec4; rest at 0).
	ivec4 starts; // x rest normals, y skin indices, z skin weights, w constraints
	ivec4 starts2; // x tethers, y adjacency offsets, z adjacency pairs, w capsules and boxes
	ivec4 starts3; // x bones
};

// Per dispatch (push constants -- the uniform buffer can't change between
// dispatches inside one compute list).
layout(push_constant, std430) uniform Pass {
	int mode;
	int batch_start;
	int batch_count;
	float frac; // substep fraction, for interpolating the animated targets
}
pass;

// Three storage buffers hold it all: Vulkan promises a shader stage four, and phones exist that bind few more. Each array
// is a range of one of them ("suballocation"); the solver lays them out (SkinnedClothSolverGPU::rt_build).

// Written by the processor only: the garment as built, then each frame's bones and body colliders. Every array starts
// on a vec4.
layout(set = 0, binding = 1, std430) restrict readonly buffer Garment {
	uvec4 garment[];
};
// Six vec4 a particle, one array after another.
layout(set = 0, binding = 2, std430) restrict buffer Particles {
	vec4 particles[];
};
// Self collision: spatial hash as per-cell linked lists of particles. The next particle of each comes first (counts.x),
// then the first of each cell.
layout(set = 0, binding = 3, std430) restrict buffer Cells {
	uint cells[];
};
layout(set = 0, binding = 4, rgba32f) uniform restrict writeonly image2D pos_image;
layout(set = 0, binding = 5, rgba32f) uniform restrict writeonly image2D nrm_image;

#define PARTICLE(m_array, m_i) particles[uint(m_array) * uint(counts.x) + uint(m_i)]
#define POS(m_i) PARTICLE(0, m_i) // xyz world position, w inverse mass (0 = pinned)
#define PREV(m_i) PARTICLE(1, m_i)
#define TARGET(m_i) PARTICLE(2, m_i)
#define TARGET_PREV(m_i) PARTICLE(3, m_i)
#define TARGET_NORMAL(m_i) PARTICLE(4, m_i) // skinned normal, this frame
#define SELF_DELTA(m_i) PARTICLE(5, m_i)
#define CELL_NEXT(m_i) cells[uint(m_i)]
#define CELL_HEAD(m_i) cells[uint(counts.x) + uint(m_i)]

// xyz bind-space position, w max distance (m)
vec4 rest(uint i) {
	return uintBitsToFloat(garment[i]);
}

// bind-space normal
vec4 rest_normal(uint i) {
	return uintBitsToFloat(garment[uint(starts.x) + i]);
}

uvec4 skin_idx(uint i) {
	return garment[uint(starts.y) + i];
}

vec4 skin_w(uint i) {
	return uintBitsToFloat(garment[uint(starts.z) + i]);
}

// xy particle indices, z rest length and w stiffness 0..1 (as float bits)
uvec4 constraint(uint i) {
	return garment[uint(starts.w) + i];
}

// x anchor particle (~0 = none), y rest distance (as float bits)
uvec2 tether(uint i) {
	uvec4 two = garment[uint(starts2.x) + (i >> 1)];
	return (i & 1u) == 0u ? two.xy : two.zw;
}

// particle -> start in adj_pair, count = next - this
uint adj_offset(uint i) {
	return garment[uint(starts2.y) + (i >> 2)][i & 3u];
}

// the other two corners of each incident triangle, winding order
uvec2 adj_pair(uint i) {
	uvec4 two = garment[uint(starts2.z) + (i >> 1)];
	return (i & 1u) == 0u ? two.xy : two.zw;
}

// per capsule: previous frame (a.xyz, ra), (b.xyz, rb), then this frame's;
// boxes from BOX_BASE: previous frame (centre.xyz, active), half-axes x, y, z, then this frame's
vec4 capsule(int i) {
	return uintBitsToFloat(garment[starts2.w + i]);
}

// world-space skinning matrices (world * bone global * bind)
mat4 bone(uint i) {
	uint at = uint(starts3.x) + i * 4u;
	return mat4(uintBitsToFloat(garment[at]), uintBitsToFloat(garment[at + 1u]), uintBitsToFloat(garment[at + 2u]), uintBitsToFloat(garment[at + 3u]));
}

uint cell_hash(ivec3 c) {
	return (uint(c.x * 73856093) ^ uint(c.y * 19349663) ^ uint(c.z * 83492791)) & uint(counts.y - 1);
}

mat4 skin_matrix(uint i) {
	uvec4 b = skin_idx(i);
	vec4 w = skin_w(i);
	return bone(b.x) * w.x + bone(b.y) * w.y + bone(b.z) * w.z + bone(b.w) * w.w;
}

vec3 skin(uint i) {
	return (skin_matrix(i) * vec4(rest(i).xyz, 1.0)).xyz;
}

vec3 skin_normal(uint i) {
	vec3 n = mat3(skin_matrix(i)) * rest_normal(i).xyz;
	float l = length(n);
	return l > 1e-8 ? n / l : vec3(0.0, 1.0, 0.0);
}

// Closest points between segments p1-q1 and p2-q2 (Ericson, Real-Time
// Collision Detection 5.1.9), as the parameters along each.
vec2 closest_segments(vec3 p1, vec3 q1, vec3 p2, vec3 q2) {
	vec3 d1 = q1 - p1;
	vec3 d2 = q2 - p2;
	vec3 r = p1 - p2;
	float a = dot(d1, d1);
	float e = dot(d2, d2);
	float f = dot(d2, r);
	float s;
	float t;
	if (a <= 1e-12) {
		s = 0.0;
		t = e > 1e-12 ? clamp(f / e, 0.0, 1.0) : 0.0;
		return vec2(s, t);
	}
	float c = dot(d1, r);
	if (e <= 1e-12) {
		return vec2(clamp(-c / a, 0.0, 1.0), 0.0);
	}
	float b = dot(d1, d2);
	float denom = a * e - b * b;
	s = denom > 1e-12 ? clamp((b * f - c * e) / denom, 0.0, 1.0) : 0.0;
	t = (b * s + f) / e;
	if (t < 0.0) {
		t = 0.0;
		s = clamp(-c / a, 0.0, 1.0);
	} else if (t > 1.0) {
		t = 1.0;
		s = clamp((b - c) / a, 0.0, 1.0);
	}
	return vec2(s, t);
}

// Keeps p outside the body capsules. Swept from prev_p (where the particle
// was at the start of the substep): a particle whose path this substep
// crossed a capsule -- carried past a limb by the max-distance limit or by
// the limb itself moving -- is stopped at the surface on the side it came
// from, instead of ending up through the limb.
void project_capsules(inout vec3 p, vec3 prev_p, float frac) {
	float thickness = gravity.w;
	for (int c = 0; c < counts2.x; c++) {
		vec4 a = mix(capsule(c * 4), capsule(c * 4 + 2), frac);
		vec4 b = mix(capsule(c * 4 + 1), capsule(c * 4 + 3), frac);
		vec3 ab = b.xyz - a.xyz;
		float len2 = max(dot(ab, ab), 1e-8);
		// Where prev_p sits relative to this capsule.
		float tp = clamp(dot(prev_p - a.xyz, ab) / len2, 0.0, 1.0);
		vec3 qp = a.xyz + ab * tp;
		vec3 dp = prev_p - qp;
		float dpl = length(dp);
		float rp = mix(a.w, b.w, tp) + thickness;
		vec2 st = closest_segments(prev_p, p, a.xyz, b.xyz);
		vec3 on_path = mix(prev_p, p, st.x);
		vec3 on_axis = a.xyz + ab * st.y;
		float r_path = mix(a.w, b.w, st.y) + thickness;
		vec3 n;
		vec3 q;
		float r;
		if (dpl >= rp * 0.98 && distance(on_path, on_axis) < r_path) {
			// Came from outside and the path crosses the capsule: stop on the
			// side it came from.
			float tq = clamp(dot(p - a.xyz, ab) / len2, 0.0, 1.0);
			q = a.xyz + ab * tq;
			r = mix(a.w, b.w, tq) + thickness;
			vec3 side = dp - ab * (dot(dp, ab) / len2);
			float sl = length(side);
			n = sl > 1e-6 ? side / sl : dp / max(dpl, 1e-6);
			vec3 d = p - q;
			// Keep the tangential part of the motion, drop what went inward.
			vec3 tangential = d - n * dot(d, n);
			p = q + tangential + n * r;
			vec3 dd = p - q;
			float ddl = length(dd);
			if (ddl < r) {
				p = q + (ddl > 1e-6 ? dd / ddl : n) * r;
			}
		} else {
			float t = clamp(dot(p - a.xyz, ab) / len2, 0.0, 1.0);
			q = a.xyz + ab * t;
			r = mix(a.w, b.w, t) + thickness;
			vec3 d = p - q;
			float dist = length(d);
			if (dist >= r) {
				continue;
			}
			n = dist > 1e-6 ? d / dist : vec3(0.0, 1.0, 0.0);
			p = q + n * r;
		}
		// Friction: bleed off tangential motion against the capsule.
		vec3 v = p - prev_p;
		vec3 vt = v - n * dot(v, n);
		p -= vt * limits.z;
	}
}

// Where the boxes start in the collider buffer (SkinnedClothSolverGPU::MAX_CAPSULES * 4).
#define BOX_BASE 256

// Keeps p outside the body boxes (box collision shapes on physical bones).
// A particle that crossed into a box this substep is stopped on the face it
// came through; one that was already inside leaves through the nearest face.
void project_boxes(inout vec3 p, vec3 prev_p, float frac) {
	float thickness = gravity.w;
	for (int k = 0; k < counts2.w; k++) {
		int base = BOX_BASE + k * 8;
		vec4 c = mix(capsule(base), capsule(base + 4), frac);
		if (c.w < 0.5) {
			continue; // disabled shape
		}
		vec3 u[3];
		vec3 e;
		for (int j = 0; j < 3; j++) {
			vec3 ax = mix(capsule(base + 1 + j).xyz, capsule(base + 5 + j).xyz, frac);
			float h = length(ax);
			u[j] = h > 1e-6 ? ax / h : vec3(0.0);
			e[j] = h + thickness;
		}
		vec3 d = p - c.xyz;
		vec3 lp = vec3(dot(d, u[0]), dot(d, u[1]), dot(d, u[2]));
		if (any(greaterThanEqual(abs(lp), e))) {
			continue;
		}
		vec3 dq = prev_p - c.xyz;
		vec3 lq = vec3(dot(dq, u[0]), dot(dq, u[1]), dot(dq, u[2]));
		int axis = 0;
		float side = 1.0;
		if (any(greaterThanEqual(abs(lq), e))) {
			// Came from outside: the face it was furthest outside of.
			vec3 out_by = abs(lq) / max(e, vec3(1e-6));
			axis = out_by.y > out_by.x ? 1 : 0;
			axis = out_by.z > out_by[axis] ? 2 : axis;
			side = lq[axis] < 0.0 ? -1.0 : 1.0;
		} else {
			// Already inside: the nearest face.
			vec3 depth = e - abs(lp);
			axis = depth.y < depth.x ? 1 : 0;
			axis = depth.z < depth[axis] ? 2 : axis;
			side = lp[axis] < 0.0 ? -1.0 : 1.0;
		}
		lp[axis] = side * e[axis];
		vec3 n = u[axis] * side;
		p = c.xyz + u[0] * lp.x + u[1] * lp.y + u[2] * lp.z;
		// Friction: bleed off tangential motion against the face.
		vec3 v = p - prev_p;
		vec3 vt = v - n * dot(v, n);
		p -= vt * limits.z;
	}
}

void main() {
	uint i = gl_GlobalInvocationID.x;
	int mode = pass.mode;

	if (mode == MODE_DISTANCE) {
		if (i >= uint(pass.batch_count)) {
			return;
		}
		uvec4 pair = constraint(uint(pass.batch_start) + i);
		vec4 c = uintBitsToFloat(pair);
		uint a = pair.x;
		uint b = pair.y;
		vec4 pa = POS(a);
		vec4 pb = POS(b);
		float wsum = pa.w + pb.w;
		if (wsum <= 0.0) {
			return;
		}
		vec3 d = pb.xyz - pa.xyz;
		float len = length(d);
		if (len < 1e-7) {
			return;
		}
		// stiffness at the reference rate, corrected to this substep (self_params.y = dt / dt_ref; Mueller et al. 2007)
		float k = 1.0 - pow(max(1.0 - c.w * step.w, 0.0), self_params.y);
		vec3 corr = d * ((len - c.z) / (len * wsum)) * k;
		vec3 qa = pa.xyz + corr * pa.w;
		vec3 qb = pb.xyz - corr * pb.w;
		// Edge collision (structural edges): keep the fabric between two
		// particles out of the body capsules too, not just the particles --
		// otherwise a round limb rolls neighboring particles aside and
		// passes between them.
		if (c.w >= 0.999) {
			for (int k = 0; k < counts2.x; k++) {
				vec4 ca = mix(capsule(k * 4), capsule(k * 4 + 2), pass.frac);
				vec4 cb = mix(capsule(k * 4 + 1), capsule(k * 4 + 3), pass.frac);
				vec2 st = closest_segments(qa, qb, ca.xyz, cb.xyz);
				vec3 on_edge = mix(qa, qb, st.x);
				vec3 on_axis = mix(ca.xyz, cb.xyz, st.y);
				float r = mix(ca.w, cb.w, st.y) + gravity.w;
				vec3 dn = on_edge - on_axis;
				float dl = length(dn);
				if (dl >= r || dl < 1e-6) {
					continue;
				}
				vec3 n = dn / dl;
				// Push the edge point out, shared by the ends by barycentric
				// weight and inverse mass.
				float wa = (1.0 - st.x) * pa.w;
				float wb = st.x * pb.w;
				float denom = (1.0 - st.x) * wa + st.x * wb;
				if (denom < 1e-6) {
					continue;
				}
				float lambda = (r - dl) / denom;
				qa += n * (lambda * wa);
				qb += n * (lambda * wb);
			}
		}
		POS(a).xyz = qa;
		POS(b).xyz = qb;
		return;
	}

	if (mode == MODE_HASH_CLEAR) {
		if (i < uint(counts.y)) {
			CELL_HEAD(i) = 0xffffffffu;
		}
		return;
	}

	if (i >= uint(counts.x)) {
		return;
	}

	if (mode == MODE_HASH_INSERT) {
		ivec3 c = ivec3(floor(POS(i).xyz / self_params.x));
		CELL_NEXT(i) = atomicExchange(CELL_HEAD(cell_hash(c)), i);
		return;
	}

	if (mode == MODE_SELF) {
		vec4 pi = POS(i);
		vec3 acc = vec3(0.0);
		if (pi.w > 0.0) {
			float h = self_params.x;
			vec3 ri = rest(i).xyz;
			ivec3 c = ivec3(floor(pi.xyz / h));
			for (int dz = -1; dz <= 1; dz++) {
				for (int dy = -1; dy <= 1; dy++) {
					for (int dx = -1; dx <= 1; dx++) {
						uint j = CELL_HEAD(cell_hash(c + ivec3(dx, dy, dz)));
						for (int guard = 0; guard < 48 && j != 0xffffffffu; guard++) {
							if (j != i) {
								vec4 pj = POS(j);
								vec3 d = pi.xyz - pj.xyz;
								float l = length(d);
								// Skip pairs that are this close in the garment
								// itself (neighbors along the surface).
								if (l < h && l > 1e-7 && distance(ri, rest(j).xyz) > h * 1.5) {
									acc += d / l * ((h - l) * pi.w / (pi.w + pj.w));
								}
							}
							j = CELL_NEXT(j);
						}
					}
				}
			}
		}
		SELF_DELTA(i) = vec4(acc * 0.5, 0.0); // relaxed: many pairs push at once
		return;
	}

	if (mode == MODE_SELF_APPLY) {
		if (POS(i).w > 0.0) {
			POS(i).xyz += SELF_DELTA(i).xyz;
		}
		return;
	}

	if (mode == MODE_SKIN) {
		TARGET_PREV(i) = TARGET(i);
		TARGET(i) = vec4(skin(i), 0.0);
		TARGET_NORMAL(i) = vec4(skin_normal(i), 0.0);
		return;
	}

	if (mode == MODE_RESET) {
		// First frame (or a teleport): start at rest on the animated pose.
		vec4 tt = vec4(skin(i), 0.0);
		TARGET(i) = tt;
		TARGET_NORMAL(i) = vec4(skin_normal(i), 0.0);
		TARGET_PREV(i) = tt;
		POS(i) = vec4(tt.xyz, rest(i).w > 0.0 ? 1.0 : 0.0);
		PREV(i) = tt;
		return;
	}

	vec3 t = mix(TARGET_PREV(i).xyz, TARGET(i).xyz, pass.frac);
	float max_dist = rest(i).w;

	if (mode == MODE_INTEGRATE) {
		vec4 p = POS(i);
		if (max_dist <= 0.0) {
			PREV(i) = vec4(p.xyz, 0.0);
			POS(i) = vec4(t, 0.0);
			return;
		}
		// Damping acts on the motion relative to the animated garment, not
		// the world: running doesn't blow the cloth back like a headwind,
		// swings and jiggle still settle.
		vec3 t_last = mix(TARGET_PREV(i).xyz, TARGET(i).xyz, max(pass.frac - 1.0 / float(max(counts.z, 1)), 0.0));
		vec3 v_anim = t - t_last;
		vec3 v = v_anim + ((p.xyz - PREV(i).xyz) - v_anim) * step.y;
		vec3 g = gravity.xyz;
		if (p.y < water.x) {
			// Under water: buoyancy takes most of the fabric's weight, and the current drags it along (Morison
			// drag, quadratic in the relative speed, as a rate the caller sets from the current's speed).
			vec3 d = p.xyz - PREV(i).xyz;
			v -= (d - water_flow.xyz * step.x) * (1.0 - exp(-water.y * step.x));
			g *= water.z;
		}
		PREV(i) = vec4(p.xyz, 0.0);
		vec3 np = p.xyz + v + g * step.x * step.x;
		POS(i) = vec4(mix(np, t, step.z), p.w);
		return;
	}

	if (mode == MODE_LIMITS) {
		vec4 p = POS(i);
		if (p.w <= 0.0) {
			return;
		}
		vec3 q = p.xyz;
		uvec2 te = tether(i);
		uint anchor = te.x;
		if (anchor != 0xffffffffu) {
			vec3 ap = POS(anchor).xyz;
			vec3 d = q - ap;
			float len = length(d);
			float allowed = uintBitsToFloat(te.y) * limits.x;
			if (len > allowed) {
				q = mix(q, ap + d * (allowed / len), limits.y);
			}
		}
		if (limits.w >= 0.0) {
			vec3 n = TARGET_NORMAL(i).xyz;
			float inward = dot(q - t, n);
			if (inward < -limits.w) {
				q -= n * (inward + limits.w);
			}
		}
		vec3 off = q - t;
		float ol = length(off);
		if (ol > max_dist) {
			q = t + off * (max_dist / ol);
		}
		// Body collision last: where a limb moves further than the painted
		// max distance allows (a leg swinging through a skirt), the cloth goes
		// past the limit rather than letting the limb show through.
		project_capsules(q, PREV(i).xyz, pass.frac);
		project_boxes(q, PREV(i).xyz, pass.frac);
		POS(i).xyz = q;
		return;
	}

	if (mode == MODE_OUTPUT) {
		vec3 p = POS(i).xyz;
		vec3 n = vec3(0.0);
		for (uint k = adj_offset(i); k < adj_offset(i + 1); k++) {
			uvec2 o = adj_pair(k);
			n += cross(POS(o.x).xyz - p, POS(o.y).xyz - p);
		}
		float nl = length(n);
		n = nl > 1e-12 ? n / nl : vec3(0.0, 1.0, 0.0);
		vec3 lp = vec3(dot(out_x.xyz, p) + out_x.w, dot(out_y.xyz, p) + out_y.w, dot(out_z.xyz, p) + out_z.w);
		vec3 ln = vec3(dot(out_x.xyz, n), dot(out_y.xyz, n), dot(out_z.xyz, n));
		float lnl = length(ln);
		ln = lnl > 1e-12 ? ln / lnl : vec3(0.0, 1.0, 0.0);
		ivec2 px = ivec2(int(i) % counts2.y, int(i) / counts2.y);
		imageStore(pos_image, px, vec4(lp, 1.0));
		imageStore(nrm_image, px, vec4(ln, 0.0));
		return;
	}
}

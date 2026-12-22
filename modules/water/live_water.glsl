#[compute]
#version 450

// PhysXLiveWater3D's virtual pipes on the GPU (physics/physx_3d/water/live_water_gpu): the same step as
// PhysXLiveWater3D::_step on the CPU (Mei, Decaudin and Hu 2007, sec. 3.1), one cell per invocation, three passes a
// substep, each reading only what the previous pass wrote:
//   0 (add): one-shot add_water() (first substep only), rain and soaking in, the sources' inflow;
//   1 (flux): each cell's four outflows, accelerated by the surface difference and scaled to what the cell holds;
//   2 (depth): the depth from the fluxes in and out, the mean flow, white water, what left over the edges.
// Streaming areas stay on the CPU (their edges trade water with the sleeping tiles every substep).

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

// state: depth [0, n), velocity x/z interleaved [n, 3n), foam [3n, 4n), volume lost this run (m^3) [4n, 5n).
// One buffer so a tick reads back in one copy.
layout(set = 0, binding = 0, std430) restrict readonly buffer Ground {
	float ground[];
};
layout(set = 0, binding = 1, std430) restrict buffer State {
	float state[];
};
layout(set = 0, binding = 2, std430) restrict buffer Flux {
	float flux[]; // 4 a cell: +x, -x, +z, -z outflow (m^3/s)
};
layout(set = 0, binding = 3, std430) restrict readonly buffer Occupied {
	float occupied[]; // height of bodies under the surface (m)
};
layout(set = 0, binding = 4, std430) restrict readonly buffer Inflow {
	float inflow[]; // the sources' inflow per cell (m/s of depth)
};
layout(set = 0, binding = 5, std430) restrict readonly buffer Added {
	float added[]; // add_water() since the last tick (m of depth)
};

layout(push_constant, std430) uniform Push {
	int pass_id;
	int nx;
	int nz;
	int flags; // 1: open edges, 2: first substep, 4: rain or soaking this step, 8: bodies, 16: one-shot adds
	float dt;
	float cell;
	float accel; // dt * g * cell
	float keep; // max(0, 1 - friction dt)
	float rain; // m of rain minus soaking this substep
	float foam_speed;
	float pad0;
	float pad1;
}
push;

const float GRAVITY = 9.81;
const float WET = 0.002;
const float NO_GROUND = -1e9;

float occ(int i) {
	return (push.flags & 8) != 0 ? occupied[i] : 0.0;
}

void main() {
	const int x = int(gl_GlobalInvocationID.x);
	const int z = int(gl_GlobalInvocationID.y);
	if (x >= push.nx || z >= push.nz) {
		return;
	}
	const int nx = push.nx;
	const int n = nx * push.nz;
	const int i = z * nx + x;
	const float g = ground[i];
	const float area = push.cell * push.cell;

	if (push.pass_id == 0) {
		if (g <= NO_GROUND) {
			return;
		}
		float d = state[i];
		if ((push.flags & 16) != 0 && (push.flags & 2) != 0) {
			d += added[i];
		}
		if ((push.flags & 4) != 0) {
			d = max(d + push.rain, 0.0);
		}
		d += inflow[i] * push.dt;
		state[i] = d;
		return;
	}

	if (push.pass_id == 1) {
		const int base = i * 4;
		if (g <= NO_GROUND) {
			flux[base] = 0.0;
			flux[base + 1] = 0.0;
			flux[base + 2] = 0.0;
			flux[base + 3] = 0.0;
			return;
		}
		const float h = g + state[i] + occ(i);
		const ivec2 dirs[4] = ivec2[](ivec2(1, 0), ivec2(-1, 0), ivec2(0, 1), ivec2(0, -1));
		float f[4];
		float total = 0.0;
		for (int k = 0; k < 4; k++) {
			const int x2 = x + dirs[k].x;
			const int z2 = z + dirs[k].y;
			float h2;
			if (x2 < 0 || z2 < 0 || x2 >= nx || z2 >= push.nz) {
				if ((push.flags & 1) == 0) {
					f[k] = 0.0;
					continue;
				}
				h2 = g;
			} else {
				const int j = z2 * nx + x2;
				// Into a hole in the ground (nothing under it): drains as over an open edge.
				h2 = ground[j] > NO_GROUND ? ground[j] + state[j] + occ(j) : g;
			}
			f[k] = max(0.0, flux[base + k] * push.keep + push.accel * (h - h2));
			total += f[k];
		}
		const float avail = state[i] * area;
		if (total * push.dt > avail) {
			const float s = total > 0.0 ? avail / (total * push.dt) : 0.0;
			for (int k = 0; k < 4; k++) {
				f[k] *= s;
			}
		}
		for (int k = 0; k < 4; k++) {
			flux[base + k] = f[k];
		}
		return;
	}

	// pass 2: depth, flow, foam, loss.
	float lost_before = (push.flags & 2) != 0 ? 0.0 : state[4 * n + i];
	if (g <= NO_GROUND) {
		state[i] = 0.0;
		state[n + 2 * i] = 0.0;
		state[n + 2 * i + 1] = 0.0;
		state[4 * n + i] = lost_before;
		return;
	}
	const int base = i * 4;
	const float f0 = flux[base];
	const float f1 = flux[base + 1];
	const float f2 = flux[base + 2];
	const float f3 = flux[base + 3];
	const float in_l = x > 0 ? flux[(i - 1) * 4 + 0] : 0.0;
	const float in_r = x < nx - 1 ? flux[(i + 1) * 4 + 1] : 0.0;
	const float in_b = z > 0 ? flux[(i - nx) * 4 + 2] : 0.0;
	const float in_t = z < push.nz - 1 ? flux[(i + nx) * 4 + 3] : 0.0;
	const float out_sum = f0 + f1 + f2 + f3;
	// Over the area's edge or into a hole: gone.
	float lost = 0.0;
	if (x == nx - 1 || ground[i + 1] <= NO_GROUND) {
		lost += f0;
	}
	if (x == 0 || ground[i - 1] <= NO_GROUND) {
		lost += f1;
	}
	if (z == push.nz - 1 || ground[i + nx] <= NO_GROUND) {
		lost += f2;
	}
	if (z == 0 || ground[i - nx] <= NO_GROUND) {
		lost += f3;
	}
	state[4 * n + i] = lost_before + lost * push.dt;
	const float d0 = state[i];
	const float d1 = max(d0 + push.dt * (in_l + in_r + in_b + in_t - out_sum) / area, 0.0);
	state[i] = d1;
	// Mean flow through the cell (their eq. 7-8), over the mean depth.
	const float wx = 0.5 * (in_l - f1 + f0 - in_r);
	const float wz = 0.5 * (in_b - f3 + f2 - in_t);
	const float d_mean = 0.5 * (d0 + d1);
	vec2 v = vec2(0.0);
	if (d_mean > WET) {
		v = vec2(wx, wz) / (push.cell * d_mean);
	}
	state[n + 2 * i] = v.x;
	state[n + 2 * i + 1] = v.y;
	const float speed = sqrt(v.x * v.x + v.y * v.y);
	const float froude = d1 > WET ? speed / sqrt(GRAVITY * d1) : 0.0;
	const float fast = clamp((speed - push.foam_speed) / push.foam_speed, 0.0, 1.0) * clamp((froude - 1.5) * 0.5, 0.0, 1.0);
	const float target = 0.8 * fast * smoothstep(0.03, 0.15, d1);
	state[3 * n + i] = max(target, state[3 * n + i] - 0.7 * push.dt);
}

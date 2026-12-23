#[compute]
#version 450

// The sand ripple automaton (GroundRipples::step_field) on the GPU, one pass per dispatch:
// saltation as a gather (each cell collects the hops that land on it, as Nilles et al. moved their GPU saltation
// from scattering with atomics to a backward gather, GRAPP 2025 "Oasis"), creep (the same stencil as the CPU), and
// avalanching as two Jacobi passes (along x, then z) from the previous values instead of the CPU's in-place sweep.
// Same rules; the sums run in another order, so heights differ from the CPU's by rounding.

#define MODE_SALT 0
#define MODE_CREEP 1
#define MODE_AVAL_X 2
#define MODE_AVAL_Z 3

layout(local_size_x = 8, local_size_y = 8, local_size_z = 1) in;

layout(push_constant, std430) uniform Push {
	int mode;
	int n;
	float q; // m this step
	float d; // creep share
	vec2 wind; // unit
	float hop; // L0, m
	float hop_gain;
	float hs; // hop saturation, m
	float inv_cell;
	float lim; // tan(repose) * cell
	int reach; // cells: the gather box half size
}
pc;

layout(set = 0, binding = 0, std430) restrict buffer HBuf {
	float h[];
};
layout(set = 0, binding = 1, std430) restrict buffer TBuf {
	float t[];
};
layout(set = 0, binding = 2, std430) restrict readonly buffer MBuf {
	float mask[];
};

int wrap(int v) {
	int r = v % pc.n;
	return r < 0 ? r + pc.n : r;
}

// What a cell sends (m) and the cell and fractions where its hop lands, as step_field works them out.
float sent(int sx, int sz, out int xa, out int za, out float fx, out float fz) {
	int i = sz * pc.n + sx;
	float qq = pc.q * mask[i];
	float l = max((pc.hop + pc.hop_gain * pc.hs * tanh(h[i] / pc.hs)) * pc.inv_cell, 0.5);
	float tx = float(sx) + l * pc.wind.x;
	float tz = float(sz) + l * pc.wind.y;
	int x0 = int(floor(tx));
	int z0 = int(floor(tz));
	fx = tx - float(x0);
	fz = tz - float(z0);
	xa = wrap(x0);
	za = wrap(z0);
	return qq;
}

float slide(float a, float b) {
	// What moves from b to a (m) past the repose: a quarter of the excess (step_field's avalanche).
	float diff = b - a;
	float ad = abs(diff);
	return ad > pc.lim ? 0.25 * (ad - pc.lim) * sign(diff) : 0.0;
}

void main() {
	int x = int(gl_GlobalInvocationID.x);
	int z = int(gl_GlobalInvocationID.y);
	if (x >= pc.n || z >= pc.n) {
		return;
	}
	int i = z * pc.n + x;
	if (pc.mode == MODE_SALT) {
		// h -> t: what stays, plus every hop that lands on this cell (the sources sit about l upwind; reach covers the
		// whole range of l and the bilinear footprint).
		int xa, za;
		float fx, fz;
		float own = sent(x, z, xa, za, fx, fz);
		float acc = h[i] - max(own, 0.0);
		int cx = int(round(-pc.wind.x * pc.hop * pc.inv_cell));
		int cz = int(round(-pc.wind.y * pc.hop * pc.inv_cell));
		for (int dz = -pc.reach; dz <= pc.reach; dz++) {
			for (int dx = -pc.reach; dx <= pc.reach; dx++) {
				int sx = wrap(x + cx + dx);
				int sz = wrap(z + cz + dz);
				float qq = sent(sx, sz, xa, za, fx, fz);
				if (qq <= 0.0) {
					continue;
				}
				int xb = xa + 1 == pc.n ? 0 : xa + 1;
				int zb = za + 1 == pc.n ? 0 : za + 1;
				if (za == z) {
					if (xa == x) {
						acc += qq * (1.0 - fx) * (1.0 - fz);
					}
					if (xb == x) {
						acc += qq * fx * (1.0 - fz);
					}
				}
				if (zb == z) {
					if (xa == x) {
						acc += qq * (1.0 - fx) * fz;
					}
					if (xb == x) {
						acc += qq * fx * fz;
					}
				}
			}
		}
		t[i] = acc;
	} else if (pc.mode == MODE_CREEP) {
		// t -> h: a share of the difference to the neighbours' mean, 1/6 each side and 1/12 each corner.
		int zu = z == 0 ? pc.n - 1 : z - 1;
		int zd = z + 1 == pc.n ? 0 : z + 1;
		int xl = x == 0 ? pc.n - 1 : x - 1;
		int xr = x + 1 == pc.n ? 0 : x + 1;
		float c = t[i];
		float side = t[z * pc.n + xl] + t[z * pc.n + xr] + t[zu * pc.n + x] + t[zd * pc.n + x];
		float corner = t[zu * pc.n + xl] + t[zu * pc.n + xr] + t[zd * pc.n + xl] + t[zd * pc.n + xr];
		h[i] = c + pc.d * (side / 6.0 + corner / 12.0 - c);
	} else if (pc.mode == MODE_AVAL_X) {
		// h -> t: the pairs with the left and right neighbours, from the values before the pass.
		int xl = x == 0 ? pc.n - 1 : x - 1;
		int xr = x + 1 == pc.n ? 0 : x + 1;
		float c = h[i];
		t[i] = c + slide(c, h[z * pc.n + xr]) - slide(h[z * pc.n + xl], c);
	} else {
		// t -> h: the same along z.
		int zu = z == 0 ? pc.n - 1 : z - 1;
		int zd = z + 1 == pc.n ? 0 : z + 1;
		float c = t[i];
		h[i] = c + slide(c, t[zd * pc.n + x]) - slide(t[zu * pc.n + x], c);
	}
}

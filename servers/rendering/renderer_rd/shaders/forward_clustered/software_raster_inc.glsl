// The compute rasterizers' triangle (software_raster.glsl, scene_compute_raster.glsl; docs/ideas/software-raster.md).
// Raster rules as the hardware's: vertices in 8 sub-pixel bits, pixel centre samples, the top-left fill rule, depth
// interpolated linearly in screen space and clipped to [0, 1]. The includer defines what a covered pixel writes:
// void raster_write(int p_x, int p_y, float p_depth).

// Top-left rule (y down, interior on the left of each edge a -> b): a top edge is horizontal with the interior below,
// a left edge goes up. Samples exactly on any other edge belong to the neighbour.
bool top_left(i64vec2 p_a, i64vec2 p_b) {
	return (p_a.y == p_b.y && p_b.x > p_a.x) || p_b.y < p_a.y;
}

int64_t edge(i64vec2 p_a, i64vec2 p_b, i64vec2 p_p) {
	return (p_b.x - p_a.x) * (p_p.y - p_a.y) - (p_b.y - p_a.y) * (p_p.x - p_a.x);
}

// A triangle of any size, wound so that p_area (twice its area, in sub-pixels squared) is positive, over the pixels of
// [p_rect_min, p_rect_max).
void raster_triangle_64(i64vec2 v[3], float z[3], int64_t area, ivec2 p_rect_min, ivec2 p_rect_max) {
	// Pixels whose centre (px + 0.5) lies in the box, inside the rectangle.
	i64vec2 lo = min(min(v[0], v[1]), v[2]);
	i64vec2 hi = max(max(v[0], v[1]), v[2]);
	ivec2 p0 = max(ivec2((lo - 128 + 255) >> 8), p_rect_min);
	ivec2 p1 = min(ivec2((hi - 128) >> 8), p_rect_max - 1);
	if (any(greaterThan(p0, p1))) {
		return;
	}
	// Top-left rule: a sample on a non top-left edge is outside (bias -1 on the integer edge value).
	int64_t bias0 = top_left(v[1], v[2]) ? 0 : -1;
	int64_t bias1 = top_left(v[2], v[0]) ? 0 : -1;
	int64_t bias2 = top_left(v[0], v[1]) ? 0 : -1;
	// Edge steps per pixel (256 sub-pixel units).
	i64vec2 d0 = i64vec2(-(v[2].y - v[1].y), v[2].x - v[1].x) * 256;
	i64vec2 d1 = i64vec2(-(v[0].y - v[2].y), v[0].x - v[2].x) * 256;
	i64vec2 d2 = i64vec2(-(v[1].y - v[0].y), v[1].x - v[0].x) * 256;
	i64vec2 s = i64vec2(p0) * 256 + 128;
	int64_t row0 = edge(v[1], v[2], s) + bias0;
	int64_t row1 = edge(v[2], v[0], s) + bias1;
	int64_t row2 = edge(v[0], v[1], s) + bias2;
	float inv_area = 1.0 / float(area);
	for (int y = p0.y; y <= p1.y; y++) {
		int64_t e0 = row0;
		int64_t e1 = row1;
		int64_t e2 = row2;
		for (int x = p0.x; x <= p1.x; x++) {
			if (e0 >= 0 && e1 >= 0 && e2 >= 0) {
				// Barycentrics from the edge values (without the bias), depth linear in screen space.
				float b0 = float(e0 - bias0) * inv_area;
				float b1 = float(e1 - bias1) * inv_area;
				float b2 = float(e2 - bias2) * inv_area;
				float depth = b0 * z[0] + b1 * z[1] + b2 * z[2];
				if (depth > 0.0 && depth <= 1.0) {
					raster_write(x, y, depth);
				}
			}
			e0 += d0.x;
			e1 += d1.x;
			e2 += d2.x;
		}
		row0 += d0.y;
		row1 += d1.y;
		row2 += d2.y;
	}
}

#ifdef RASTER_SMALL_TRIANGLES

// The same in 32-bit integers, for boxes of at most RASTER_SMALL_SPAN pixels a side: relative to the triangle's own
// corner every edge value stays under 2 x (127 x 256)^2 < 2^31. The corners are relative to p_origin (a whole pixel).
#define RASTER_SMALL_SPAN 126

bool top_left_32(ivec2 p_a, ivec2 p_b) {
	return (p_a.y == p_b.y && p_b.x > p_a.x) || p_b.y < p_a.y;
}

int edge_32(ivec2 p_a, ivec2 p_b, ivec2 p_p) {
	return (p_b.x - p_a.x) * (p_p.y - p_a.y) - (p_b.y - p_a.y) * (p_p.x - p_a.x);
}

void raster_triangle_32(ivec2 v[3], float z[3], int area, ivec2 p_origin, ivec2 p_rect_min, ivec2 p_rect_max) {
	ivec2 lo = min(min(v[0], v[1]), v[2]);
	ivec2 hi = max(max(v[0], v[1]), v[2]);
	ivec2 p0 = max((lo - 128 + 255) >> 8, p_rect_min - p_origin);
	ivec2 p1 = min((hi - 128) >> 8, p_rect_max - 1 - p_origin);
	if (any(greaterThan(p0, p1))) {
		return;
	}
	int bias0 = top_left_32(v[1], v[2]) ? 0 : -1;
	int bias1 = top_left_32(v[2], v[0]) ? 0 : -1;
	int bias2 = top_left_32(v[0], v[1]) ? 0 : -1;
	ivec2 d0 = ivec2(-(v[2].y - v[1].y), v[2].x - v[1].x) * 256;
	ivec2 d1 = ivec2(-(v[0].y - v[2].y), v[0].x - v[2].x) * 256;
	ivec2 d2 = ivec2(-(v[1].y - v[0].y), v[1].x - v[0].x) * 256;
	ivec2 s = p0 * 256 + 128;
	int row0 = edge_32(v[1], v[2], s) + bias0;
	int row1 = edge_32(v[2], v[0], s) + bias1;
	int row2 = edge_32(v[0], v[1], s) + bias2;
	float inv_area = 1.0 / float(area);
	float z1 = (z[1] - z[0]) * inv_area;
	float z2 = (z[2] - z[0]) * inv_area;
	// A thin blade covers few of its box's pixels: past a few pixels a row starts and ends where its edges cross it, as
	// Nanite's scanline path. The crossings are floats, a pixel wide of the mark either way; the integers decide.
	bool scanline = p1.x - p0.x > 4;
	vec3 crossing = scanline ? 1.0 / vec3(d0.x != 0 ? d0.x : 1, d1.x != 0 ? d1.x : 1, d2.x != 0 ? d2.x : 1) : vec3(0.0);
	ivec3 dx = ivec3(d0.x, d1.x, d2.x);
	for (int y = p0.y; y <= p1.y; y++) {
		int from = 0;
		int to = p1.x - p0.x;
		if (scanline) {
			vec3 at = -vec3(row0, row1, row2) * crossing;
			ivec3 lo_x = ivec3(floor(clamp(at, vec3(-2.0), vec3(1024.0))));
			for (int k = 0; k < 3; k++) {
				if (dx[k] > 0) {
					from = max(from, lo_x[k]);
				} else if (dx[k] < 0) {
					to = min(to, lo_x[k] + 1);
				}
			}
		}
		int e0 = row0 + from * d0.x;
		int e1 = row1 + from * d1.x;
		int e2 = row2 + from * d2.x;
		for (int x = p0.x + from; x <= p0.x + to; x++) {
			if ((e0 | e1 | e2) >= 0) {
				float depth = z[0] + float(e1 - bias1) * z1 + float(e2 - bias2) * z2;
				if (depth > 0.0 && depth <= 1.0) {
					raster_write(p_origin.x + x, p_origin.y + y, depth);
				}
			}
			e0 += d0.x;
			e1 += d1.x;
			e2 += d2.x;
		}
		row0 += d0.y;
		row1 += d1.y;
		row2 += d2.y;
	}
}

#endif // RASTER_SMALL_TRIANGLES

// Replays the path tracer's streamed cluster LOD cut (servers/rendering/renderer_rd/forward_clustered/rt_cluster_cut.h)
// on hierarchies the engine dumped (BERLENGA_CLUSTER_PAGES_DUMP=DIR, MeshStorage's _dump_cluster_pages), against a
// simulated page pool: parents-first loads, a page budget, LRU eviction of untouched leaves of the resident subgraph.
// Every frame checks that the cut covers the mesh exactly once (no hole, no overlap); with an unlimited pool, that the
// settled cut equals the unstreamed one. A second pass gates the cut as hit-based streaming does (RTClusters::_cut(),
// copies only bounces reach): a hierarchy group traces finer than its simplification only while it is demanded, the
// same answer for its own rows and the rows simplified from it; here the demand is random per group, redrawn every 8
// frames, and the cut must still cover the mesh exactly once.
//
// Build: g++ -std=c++17 -O2 -I servers/rendering/renderer_rd/forward_clustered tools/cluster_cut_check.cpp -o /tmp/cluster_cut_check
// Run:   /tmp/cluster_cut_check DIR/pages_*.bin

#include "rt_cluster_cut.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <vector>

static const uint32_t ROW_SIZE = 112;

struct Dump {
	uint32_t clusters = 0, page_groups = 0, offsets = 0, parents = 0;
	std::vector<uint8_t> table;
	std::vector<uint32_t> cluster_group, cluster_source;
	std::vector<int32_t> cluster_refined;
	std::vector<uint32_t> refined_offsets, refined_groups, depth, parent_offsets, parent_list;
};

template <typename T>
static bool read_vec(FILE *f, std::vector<T> &v, size_t n) {
	v.resize(n);
	return n == 0 || fread(v.data(), sizeof(T), n, f) == n;
}

static bool load(const char *path, Dump &d) {
	FILE *f = fopen(path, "rb");
	if (!f) {
		return false;
	}
	uint32_t c[4];
	bool ok = fread(c, 4, 4, f) == 4;
	d.clusters = c[0], d.page_groups = c[1], d.offsets = c[2], d.parents = c[3];
	ok = ok && read_vec(f, d.table, size_t(d.clusters) * ROW_SIZE) && read_vec(f, d.cluster_group, d.clusters) && read_vec(f, d.cluster_source, d.clusters) &&
			read_vec(f, d.cluster_refined, d.clusters) && read_vec(f, d.refined_offsets, d.offsets) && read_vec(f, d.refined_groups, d.page_groups) &&
			read_vec(f, d.depth, d.page_groups) && read_vec(f, d.parent_offsets, d.page_groups + 1) && read_vec(f, d.parent_list, d.parents);
	fclose(f);
	return ok;
}

struct Row {
	float self[4], refined[4], self_error, refined_error;
};

int main(int argc, char **argv) {
	int failures = 0;
	for (int a = 1; a < argc; a++) {
		Dump d;
		if (!load(argv[a], d)) {
			printf("FAIL %s: can't read\n", argv[a]);
			failures++;
			continue;
		}
		const uint32_t hgroups = d.offsets - 1;
		std::vector<Row> rows(d.clusters);
		std::vector<RTCutRow> cut(d.clusters);
		for (uint32_t i = 0; i < d.clusters; i++) {
			float f[28];
			memcpy(f, d.table.data() + size_t(i) * ROW_SIZE, sizeof(f));
			memcpy(rows[i].self, &f[16], 16);
			memcpy(rows[i].refined, &f[20], 16);
			rows[i].self_error = f[24];
			rows[i].refined_error = f[25];
			// As RTClusters::_dag_template maps them.
			const uint32_t own = d.cluster_source[i];
			cut[i].page_group = d.cluster_group[i];
			cut[i].self_first = d.refined_offsets[own];
			cut[i].self_count = d.refined_offsets[own + 1] - cut[i].self_first;
			if (d.cluster_refined[i] >= 0) {
				const uint32_t r = uint32_t(d.cluster_refined[i]);
				cut[i].refined_first = d.refined_offsets[r];
				cut[i].refined_count = d.refined_offsets[r + 1] - cut[i].refined_first;
			}
		}
		// Hierarchy structure for the exact-cover check.
		std::vector<std::vector<uint32_t>> members(hgroups), made_from(hgroups);
		std::vector<uint32_t> hdepth(hgroups, 0);
		for (uint32_t i = 0; i < d.clusters; i++) {
			members[d.cluster_source[i]].push_back(i);
			if (d.cluster_refined[i] >= 0) {
				made_from[d.cluster_refined[i]].push_back(i);
			}
			hdepth[d.cluster_source[i]] = d.depth[d.cluster_group[i]];
		}
		std::vector<uint32_t> horder(hgroups);
		for (uint32_t h = 0; h < hgroups; h++) {
			horder[h] = h;
		}
		std::sort(horder.begin(), horder.end(), [&](uint32_t x, uint32_t y) { return hdepth[x] > hdepth[y]; });
		// Exact cover: undo the cut coarse to fine (a group's stand-ins all present -> its own clusters); valid when
		// that ends at every original cluster once.
		uint32_t failed_group = UINT32_MAX;
		const auto covers_once = [&](const std::vector<uint32_t> &drawn, const char *&why) -> bool {
			std::vector<int> count(d.clusters, 0);
			for (uint32_t k : drawn) {
				count[k]++;
			}
			for (uint32_t h : horder) {
				const std::vector<uint32_t> &s = made_from[h];
				uint32_t present = 0;
				for (uint32_t k : s) {
					present += count[k] > 0 ? 1 : 0;
					if (count[k] > 1) {
						why = "overlap";
						return false;
					}
				}
				if (present == 0) {
					continue;
				}
				if (present != s.size()) {
					failed_group = h;
					why = "hole (part of a group's stand-ins)";
					return false;
				}
				for (uint32_t k : s) {
					count[k]--;
				}
				for (uint32_t k : members[h]) {
					count[k]++;
				}
			}
			for (uint32_t k = 0; k < d.clusters; k++) {
				// Leaf-card rows (own error below 0, MeshStorage::ClusterCards) drop by the main camera's distance, which
				// this check has no model of: they may be drawn or not, never twice.
				if (rows[k].self_error < 0.0f ? count[k] > 1 : count[k] != (d.cluster_refined[k] < 0 ? 1 : 0)) {
					why = count[k] > 1 ? "overlap" : "hole";
					return false;
				}
			}
			return true;
		};
		// Children of each page group (for eviction: only leaves of the resident subgraph go).
		std::vector<std::vector<uint32_t>> children(d.page_groups);
		std::vector<bool> root(d.page_groups);
		for (uint32_t g = 0; g < d.page_groups; g++) {
			root[g] = d.parent_offsets[g] == d.parent_offsets[g + 1];
			for (uint32_t k = d.parent_offsets[g]; k < d.parent_offsets[g + 1]; k++) {
				children[d.parent_list[k]].push_back(g);
			}
		}
		uint32_t roots = 0;
		for (uint32_t g = 0; g < d.page_groups; g++) {
			roots += root[g] ? 1 : 0;
		}
		std::mt19937 rng(1234);
		uint32_t frames = 0, bad = 0, mismatched = 0, max_drawn = 0, min_drawn = UINT32_MAX;
		const char *first_why = nullptr;
		const uint32_t budgets[] = { 0, 4, 16, 64 }; // Pages past the roots (0: unlimited).
		std::vector<char> demanded(hgroups, 1);
		for (uint32_t pass = 0; pass < 8; pass++) {
			const bool gated = pass >= 4;
			const uint32_t budget = budgets[pass % 4];
			{
				std::vector<bool> resident(root);
				std::vector<uint64_t> last_touch(d.page_groups, 0);
				uint64_t frame = 1;
				for (uint32_t view = 0; view < 24; view++) {
					// A camera on a sphere around the mesh, nearer and farther; threshold for 1 px at 1080p, 60 degrees.
					const float dist = 0.6f * std::pow(1.6f, float(rng() % 14));
					const float th = 2.0f / (1080.0f * 1.732f) * (1.0f + float(rng() % 4));
					float cam[3] = { float(rng() % 2001) / 1000.0f - 1.0f, float(rng() % 2001) / 1000.0f - 1.0f, float(rng() % 2001) / 1000.0f - 1.0f };
					const float len = std::sqrt(cam[0] * cam[0] + cam[1] * cam[1] + cam[2] * cam[2]) + 1e-6f;
					for (float &x : cam) {
						x = x / len * dist;
					}
					const auto seen = [&](const float *s, float e) -> float {
						if (!(e < 1e30f)) {
							return INFINITY;
						}
						const float dx = s[0] - cam[0], dy = s[1] - cam[1], dz = s[2] - cam[2];
						return e / std::max(std::sqrt(dx * dx + dy * dy + dz * dz) - s[3], 0.05f);
					};
					std::vector<uint32_t> drawn;
					for (uint32_t step = 0; step < 40; step++, frame++) {
						std::vector<std::pair<float, uint32_t>> requests;
						drawn.clear();
						if (gated && step % 8 == 0) {
							for (char &g : demanded) {
								g = char(rng() % 3 != 0);
							}
						}
						// Opened only while demanded and every group made from its simplification is opened too, so the
					// gated acceptability stays monotone down the hierarchy (as RTClusters::_cut()).
					std::vector<signed char> open(hgroups, -1);
					std::function<bool(int32_t, float)> demand = [&](int32_t h, float e) -> bool {
						if (!gated || h < 0 || !(e < 1e30f)) {
							return true;
						}
						signed char &o = open[h];
						if (o < 0) {
							bool r = demanded[h] != 0;
							for (uint32_t k : made_from[h]) {
								r = r && demand(int32_t(d.cluster_source[k]), rows[k].self_error < 1e30f ? rows[k].self_error : INFINITY);
							}
							o = r ? 1 : 0;
						}
						return o != 0;
					};
						rt_cluster_cut_resident(
								d.clusters, cut.data(), d.refined_groups.data(),
								[&](uint32_t k) { return seen(rows[k].self, rows[k].self_error) > th && demand(int32_t(d.cluster_source[k]), rows[k].self_error); },
								[&](uint32_t k) {
									const float want = seen(rows[k].refined, rows[k].refined_error) / th;
									return (want > 1.0f && !demand(d.cluster_refined[k], rows[k].refined_error)) ? 0.0f : want;
								},
								[&](uint32_t g) { return bool(resident[g]); },
								[&](uint32_t g, float p) { requests.push_back({ p, g }); },
								[&](uint32_t g) { last_touch[g] = frame; },
								[&](uint32_t k) { drawn.push_back(k); });
						frames++;
						max_drawn = std::max<uint32_t>(max_drawn, drawn.size());
						min_drawn = std::min<uint32_t>(min_drawn, drawn.size());
						const char *why = nullptr;
						if (!covers_once(drawn, why)) {
							if (getenv("CUT_VERBOSE")) {
								printf("  bad: budget=%u view=%u step=%u %s group=%u depth=%u\n", budget, view, step, why, failed_group, failed_group < hgroups ? hdepth[failed_group] : 0);
								if (failed_group < hgroups) {
									const auto res = [&](uint32_t f, uint32_t n) {
										bool r = n > 0;
										for (uint32_t i = 0; i < n; i++) {
											r = r && resident[d.refined_groups[f + i]];
										}
										return r;
									};
									for (uint32_t k : made_from[failed_group]) {
										const bool in = std::find(drawn.begin(), drawn.end(), k) != drawn.end();
										printf("    standin %u drawn=%d own_h=%u own_res=%d self_coarse=%d want=%.3f finer_res=%d self_err=%g ref_err=%g\n", k, in, d.cluster_source[k],
												res(cut[k].self_first, cut[k].self_count), seen(rows[k].self, rows[k].self_error) > th, seen(rows[k].refined, rows[k].refined_error) / th,
												res(cut[k].refined_first, cut[k].refined_count), rows[k].self_error, rows[k].refined_error);
									}
									for (uint32_t k : members[failed_group]) {
										const bool in = std::find(drawn.begin(), drawn.end(), k) != drawn.end();
										printf("    member %u drawn=%d\n", k, in);
									}
								}
							}
							bad++;
							first_why = first_why ? first_why : why;
						}
						// The pool: a few loads a frame, highest priority first, parents first.
						std::sort(requests.begin(), requests.end(), [](auto &x, auto &y) { return x.first > y.first; });
						uint32_t loads = 0;
						for (auto &r : requests) {
							const uint32_t g = r.second;
							if (resident[g] || loads >= 4) {
								continue;
							}
							bool parents_in = true;
							for (uint32_t k = d.parent_offsets[g]; k < d.parent_offsets[g + 1]; k++) {
								parents_in = parents_in && resident[d.parent_list[k]];
							}
							if (!parents_in) {
								continue;
							}
							uint32_t count = 0;
							for (uint32_t x = 0; x < d.page_groups; x++) {
								count += (resident[x] && !root[x]) ? 1 : 0;
							}
							if (budget && count >= budget) {
								// Evict the least recently touched leaf of the resident subgraph, not touched this frame.
								uint32_t victim = UINT32_MAX;
								for (uint32_t x = 0; x < d.page_groups; x++) {
									if (!resident[x] || root[x] || last_touch[x] == frame) {
										continue;
									}
									bool parent_of_load = false; // The page it makes room for needs its parents in.
									for (uint32_t k = d.parent_offsets[g]; k < d.parent_offsets[g + 1]; k++) {
										parent_of_load = parent_of_load || d.parent_list[k] == x;
									}
									if (parent_of_load) {
										continue;
									}
									bool leaf = true;
									for (uint32_t ch : children[x]) {
										leaf = leaf && !resident[ch];
									}
									if (leaf && (victim == UINT32_MAX || last_touch[x] < last_touch[victim])) {
										victim = x;
									}
								}
								if (victim == UINT32_MAX) {
									continue;
								}
								resident[victim] = false;
							}
							resident[g] = true;
							loads++;
						}
					}
					// Unlimited pool, settled: the streamed cut is the plain one.
					if (budget == 0 && !gated) {
						std::vector<uint32_t> plain;
						for (uint32_t k = 0; k < d.clusters; k++) {
							if (seen(rows[k].self, rows[k].self_error) > th && (rows[k].refined_error < 0.0f || seen(rows[k].refined, rows[k].refined_error) <= th)) {
								plain.push_back(k);
							}
						}
						mismatched += plain != drawn ? 1 : 0;
					}
				}
			}
		}
		const bool ok = bad == 0 && mismatched == 0;
		failures += ok ? 0 : 1;
		printf("%s %s: clusters=%u page_groups=%u roots=%u frames=%u bad=%u%s%s settled_mismatch=%u drawn=%u..%u\n", ok ? "OK" : "FAIL", argv[a], d.clusters,
				d.page_groups, roots, frames, bad, first_why ? " first=" : "", first_why ? first_why : "", mismatched, min_drawn, max_drawn);
	}
	return failures ? 1 : 0;
}

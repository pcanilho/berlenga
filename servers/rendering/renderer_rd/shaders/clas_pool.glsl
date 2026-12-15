#[compute]

#version 450

#VERSION_DEFINES

// The persistent CLAS pool's device allocator (docs/ideas/geometry-streaming-pool.md step 5), after nvpro
// vk_lod_clusters docs/clas_allocation.md: one bit per 128-byte unit of the pool, one allocation per streamed group,
// at least min_units long and never moved once placed (cached BLASes keep their CLAS addresses). Per frame, in this
// order, each pass a dispatch of this shader (push constant mode):
//   MODE_UNLOAD      one thread per unloaded group: clear its bits.
//   MODE_GAPS        one thread per sector: free runs of bits as gaps, cut at max_units (no gap spans a sector);
//                    counts per gap size.
//   MODE_BIN_SETUP   one thread: each size's range in the binned list (prefix sum).
//   MODE_BIN_INSERT  one thread per gap: its position into its size's range.
//   MODE_LOAD        one thread per loaded group: the group's CLAS (built into scratch, sizes from the build) take a
//                    gap of their size or a little bigger (nvpro: 16 tries, 1 unit growth), else a max-size gap. The
//                    host never loads more groups than max-size gaps are left (MODE_STATUS), so every group fits.
//                    Appends the moves (scratch -> pool; their count is the move build's record count) and writes
//                    the persistent CLAS address of each cluster.
//   MODE_STATUS      one thread: max-size gaps left, for the host's load budget.
// Plain atomics only (no subgroup operations), so it runs the same on lavapipe as on the GPU.

#define MODE_UNLOAD 0
#define MODE_GAPS 1
#define MODE_BIN_SETUP 2
#define MODE_BIN_INSERT 3
#define MODE_LOAD 4
#define MODE_STATUS 5

#define UNIT_SHIFT 7 // 128 bytes.

layout(local_size_x = 64, local_size_y = 1, local_size_z = 1) in;

layout(set = 0, binding = 0, std430) buffer restrict UsedBits {
	uint data[];
}
used_bits;

layout(set = 0, binding = 1, std430) buffer restrict SectorBits {
	uint data[];
}
sector_bits; // Set: the sector may hold allocations (the gap pass clears it when it finds none).

layout(set = 0, binding = 2, std430) buffer restrict Gaps {
	uvec2 data[]; // Position, size, in units.
}
gaps;

struct Bin {
	int count; // Gaps of this size found by MODE_GAPS.
	uint offset; // Their range in the binned list.
	int remaining; // Taken from the top by MODE_LOAD.
	uint fill; // MODE_BIN_INSERT's cursor.
};

layout(set = 0, binding = 3, std430) buffer restrict Bins {
	Bin data[]; // One per size, min_units .. max_units.
}
bins;

layout(set = 0, binding = 4, std430) buffer restrict BinnedGaps {
	uint data[];
}
binned_gaps;

layout(set = 0, binding = 5, std430) buffer restrict State {
	// Cleared before each update.
	uint gap_count;
	uint gaps_dropped; // Gaps past the list's capacity (should stay 0).
	uint not_found; // Loads that found no gap (0 when the host keeps to the budget).
	uint too_big; // Groups larger than max_units.
	uint move_count; // Moves written this update: the move build's record count.
	// Kept.
	int used_units;
	uint worst_case_gaps; // Max-size gaps left after this update's loads.
	uint serial; // The update this status belongs to.
}
state;

layout(set = 0, binding = 6, std430) buffer restrict GroupAllocations {
	uvec2 data[]; // Per group slot: position, size, in units (size 0: none).
}
group_allocations;

layout(set = 0, binding = 7, std430) buffer restrict readonly Loads {
	uvec4 data[]; // Group slot, first built CLAS, cluster count, first cluster slot.
}
loads;

layout(set = 0, binding = 8, std430) buffer restrict readonly Unloads {
	uint data[]; // Group slots.
}
unloads;

layout(set = 0, binding = 9, std430) buffer restrict readonly BuiltSizes {
	uint data[]; // Bytes of each CLAS built into scratch this frame (the build's destination sizes).
}
built_sizes;

layout(set = 0, binding = 10, std430) buffer restrict readonly BuiltAddresses {
	uvec2 data[]; // Their scratch addresses (the build's implicit destinations).
}
built_addresses;

layout(set = 0, binding = 11, std430) buffer restrict writeonly MoveSources {
	uvec2 data[]; // Move records: the source address (VkClusterAccelerationStructureMoveObjectsInfoNV).
}
move_sources;

layout(set = 0, binding = 12, std430) buffer restrict writeonly MoveDestinations {
	uvec2 data[];
}
move_destinations;

layout(set = 0, binding = 13, std430) buffer restrict writeonly ClasAddresses {
	uvec2 data[]; // Per cluster slot: its CLAS in the pool.
}
clas_addresses;

layout(push_constant, std430) uniform Params {
	uint mode;
	uint count; // Threads with work: unloads, sectors, gaps, loads.
	uint sector_words; // 32-bit words of used_bits per sector.
	uint sector_count;
	uint min_units;
	uint max_units;
	uint max_gaps;
	uint clas_alignment; // Bytes; each CLAS starts at a multiple of it.
	uvec2 pool_address; // Device address of the pool's first unit.
	uint serial;
	uint pad;
}
params;

void set_range(uint p_pos, uint p_units, bool p_used) {
	const uint last = p_pos + p_units - 1;
	const uint w0 = p_pos >> 5;
	const uint w1 = last >> 5;
	for (uint w = w0; w <= w1; w++) {
		const uint lo = w == w0 ? (p_pos & 31) : 0;
		const uint hi = w == w1 ? (last & 31) : 31;
		const uint mask = (hi == 31 ? 0xFFFFFFFFu : ((1u << (hi + 1)) - 1)) & ~((1u << lo) - 1);
		if (p_used) {
			atomicOr(used_bits.data[w], mask);
		} else {
			atomicAnd(used_bits.data[w], ~mask);
		}
	}
}

uvec2 address_add(uvec2 p_address, uint p_bytes_lo, uint p_bytes_hi) {
	uint carry;
	const uint lo = uaddCarry(p_address.x, p_bytes_lo, carry);
	return uvec2(lo, p_address.y + p_bytes_hi + carry);
}

uvec2 unit_address(uint p_unit) {
	// p_unit << 7 as 64 bits.
	return address_add(params.pool_address, p_unit << UNIT_SHIFT, p_unit >> (32 - UNIT_SHIFT));
}

void emit_gap(uint p_pos, uint p_units) {
	const uint index = atomicAdd(state.gap_count, 1);
	if (index >= params.max_gaps) {
		atomicAdd(state.gaps_dropped, 1);
		return;
	}
	gaps.data[index] = uvec2(p_pos, p_units);
	atomicAdd(bins.data[p_units - params.min_units].count, 1);
}

// A free run [p_begin, p_end): max-size gaps, then the rest if it is at least min_units.
void emit_run(uint p_begin, uint p_end) {
	uint pos = p_begin;
	while (p_end - pos >= params.max_units) {
		emit_gap(pos, params.max_units);
		pos += params.max_units;
	}
	if (p_end - pos >= params.min_units) {
		emit_gap(pos, p_end - pos);
	}
}

bool take_gap(uint p_units, out uint r_pos) {
	const Bin bin = bins.data[p_units - params.min_units];
	const int index = atomicAdd(bins.data[p_units - params.min_units].remaining, -1);
	if (index < 1) {
		return false;
	}
	r_pos = binned_gaps.data[bin.offset + uint(index - 1)];
	return true;
}

void main() {
	const uint id = gl_GlobalInvocationID.x;

	if (params.mode == MODE_BIN_SETUP || params.mode == MODE_STATUS) {
		if (id != 0) {
			return;
		}
		if (params.mode == MODE_BIN_SETUP) {
			uint offset = 0;
			for (uint s = params.min_units; s <= params.max_units; s++) {
				const int count = bins.data[s - params.min_units].count;
				bins.data[s - params.min_units].offset = offset;
				bins.data[s - params.min_units].fill = offset;
				bins.data[s - params.min_units].remaining = count;
				offset += uint(count);
			}
		} else {
			state.worst_case_gaps = uint(max(bins.data[params.max_units - params.min_units].remaining, 0));
			state.serial = params.serial;
		}
		return;
	}

	if (id >= params.count) {
		return;
	}

	if (params.mode == MODE_UNLOAD) {
		const uint slot = unloads.data[id];
		const uvec2 allocation = group_allocations.data[slot];
		if (allocation.y > 0) {
			set_range(allocation.x, allocation.y, false);
			atomicAdd(state.used_units, -int(allocation.y));
		}
		group_allocations.data[slot] = uvec2(0);
		return;
	}

	if (params.mode == MODE_GAPS) {
		const uint sector = id;
		const uint first_word = sector * params.sector_words;
		const uint sector_begin = first_word << 5;
		const uint sector_end = (first_word + params.sector_words) << 5;
		if ((sector_bits.data[sector >> 5] & (1u << (sector & 31))) == 0) {
			emit_run(sector_begin, sector_end); // Known empty: no scan.
			return;
		}
		bool any_used = false;
		bool open = false;
		uint run_begin = 0;
		for (uint w = 0; w < params.sector_words; w++) {
			const uint word = used_bits.data[first_word + w];
			const uint word_unit = (first_word + w) << 5;
			if (word == 0u) {
				if (!open) {
					open = true;
					run_begin = word_unit;
				}
				continue;
			}
			any_used = true;
			if (word == 0xFFFFFFFFu) {
				if (open) {
					emit_run(run_begin, word_unit);
					open = false;
				}
				continue;
			}
			uint bit = 0;
			while (bit < 32) {
				const bool used = ((word >> bit) & 1u) != 0;
				if (used && open) {
					emit_run(run_begin, word_unit + bit);
					open = false;
				} else if (!used && !open) {
					open = true;
					run_begin = word_unit + bit;
				}
				// Skip to the next bit of the other state.
				const uint rest = (used ? ~word : word) >> bit;
				bit = rest == 0u ? 32 : bit + uint(findLSB(rest));
			}
		}
		if (open) {
			emit_run(run_begin, sector_end);
		}
		if (!any_used) {
			atomicAnd(sector_bits.data[sector >> 5], ~(1u << (sector & 31)));
		}
		return;
	}

	if (params.mode == MODE_BIN_INSERT) {
		if (id >= min(state.gap_count, params.max_gaps)) {
			return;
		}
		const uvec2 gap = gaps.data[id];
		const uint at = atomicAdd(bins.data[gap.y - params.min_units].fill, 1);
		binned_gaps.data[at] = gap.x;
		return;
	}

	if (params.mode == MODE_LOAD) {
		const uvec4 load = loads.data[id];
		const uint slot = load.x;
		const uint first_built = load.y;
		const uint clusters = load.z;
		const uint first_cluster = load.w;
		const uint align_mask = params.clas_alignment - 1;

		uint bytes = 0;
		for (uint c = 0; c < clusters; c++) {
			bytes += (built_sizes.data[first_built + c] + align_mask) & ~align_mask;
		}
		const uint request = max((bytes + (1u << UNIT_SHIFT) - 1) >> UNIT_SHIFT, params.min_units);

		bool found = false;
		uint pos = 0;
		uint units = request;
		if (request > params.max_units) {
			atomicAdd(state.too_big, 1);
		} else {
			// A gap of the size asked for or a little bigger; the whole gap goes to the group (no slivers left behind).
			for (uint s = request; s <= min(request + 16, params.max_units) && !found; s++) {
				if (take_gap(s, pos)) {
					found = true;
					units = s;
				}
			}
			if (!found && take_gap(params.max_units, pos)) {
				// A worst-case gap: keep its tail free unless it is too small to use.
				found = true;
				units = request + params.min_units >= params.max_units ? params.max_units : request;
			}
			if (!found) {
				atomicAdd(state.not_found, 1);
			}
		}

		if (!found) {
			group_allocations.data[slot] = uvec2(0);
			for (uint c = 0; c < clusters; c++) {
				clas_addresses.data[first_cluster + c] = uvec2(0); // Not resident: the caller drops the group.
			}
			return;
		}

		set_range(pos, units, true);
		const uint sector = (pos >> 5) / params.sector_words;
		atomicOr(sector_bits.data[sector >> 5], 1u << (sector & 31));
		atomicAdd(state.used_units, int(units));
		group_allocations.data[slot] = uvec2(pos, units);

		uvec2 address = unit_address(pos);
		const uint first_move = atomicAdd(state.move_count, clusters);
		for (uint c = 0; c < clusters; c++) {
			move_sources.data[first_move + c] = built_addresses.data[first_built + c];
			move_destinations.data[first_move + c] = address;
			clas_addresses.data[first_cluster + c] = address;
			address = address_add(address, (built_sizes.data[first_built + c] + align_mask) & ~align_mask, 0);
		}
	}
}
